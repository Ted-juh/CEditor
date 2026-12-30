// EditorDock — see EditorDock.h. Ported in behaviour from the old program's docked editor pane
// (PluginEditorHost, with HostRuntimeShell placing it): a stack of cards, each a header and an
// editor at its own size; one vertical bar for the stack, a horizontal bar for each card whose
// editor is wider than the pane; the pane as wide as the widest editor plus the stack's bar (at
// least 320), never narrower than 280 or wider than half the window. Bars are 24 units thick, as
// the old pane's were, to be easy to grab.
//
// What is new against the old pane is the fly-out: a card's horizontal bar slides its editor out
// to the left over the page, rather than scrolling it inside the card. The editor's area (the
// holder) moves out by as much as the bar, up to the window less a strip of the page; past that,
// the editor slides inside the holder. So at the start the card shows the editor's left part, and
// at the end the editor's right edge is at the pane's, its left part out over the page.
//
// Which bars show is worked out from the sizes, never from a client area, in two passes, as the
// old pane did: the stack's bar takes width from the cards, which can give a card its bar, which
// makes the stack taller.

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
// In the desktop's logical units.
constexpr int minimumWidth = 280;
constexpr int preferredMinimum = 320;   // the old pane's least preferred width
constexpr int pageStrip = 64;           // how much of the page a flown-out editor always leaves at the left
constexpr int barThickness = 24;
constexpr int headerHeight = 28;
constexpr int retractWidth = 38;
constexpr int buttonInset = 4;
constexpr int lineStep = 40;
constexpr int wheelStep = 60;
constexpr int pollMilliseconds = 80;
constexpr int ticksBeforeFlyingIn = 4;   // about a third of a second outside

using Rect = EditorDock::Rect;
using Button = EditorDock::Button;

/** The pane in a window `width` by `height` (in the units the platform places children in);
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

bool contains (const Rect& a, int x, int y)
{
    return x >= a.x && x < a.x + a.width && y >= a.y && y < a.y + a.height;
}

bool same (const Rect& a, const Rect& b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

/** A card's header, `width` by `height`: the name at the left; at the right "x", then "-" or "+",
    then ">>" while the editor is wider than the card. */
struct HeaderParts
{
    Rect title, retract, collapse, close;
    bool retractShown = false;

    HeaderParts (int width, int height, int retractUnits, bool withRetract) : retractShown (withRetract)
    {
        close = { width - height, 0, height, height };
        collapse = { close.x - height, 0, height, height };
        retract = withRetract ? Rect { collapse.x - retractUnits, 0, retractUnits, height } : Rect {};
        const int right = withRetract ? retract.x : collapse.x;
        title = { 6, 0, std::max (0, right - 12), height };
    }

    Button at (int x, int y) const
    {
        if (contains (close, x, y)) return Button::close;
        if (contains (collapse, x, y)) return Button::collapse;
        if (retractShown && contains (retract, x, y)) return Button::retract;
        return Button::none;
    }
};

Rect inset (const Rect& r, int by)
{
    return { r.x + by, r.y + by, std::max (0, r.width - 2 * by), std::max (0, r.height - 2 * by) };
}

#if defined (_WIN32)

LRESULT CALLBACK dockProc (HWND, UINT, WPARAM, LPARAM);

struct BarState { bool shown = false; int content = -1, page = -1; };

struct NativeCard
{
    HWND header = nullptr;      // a child of the pane
    HWND bar = nullptr;         // a child of the pane: a scroll bar control
    HWND holder = nullptr;      // a child of the main window, so it can go out over the page
    BarState barState;
    std::wstring title;
    bool retract = false, collapsed = false;
    int shift = 0;              // the header is drawn this far up (cut at the pane's top)
};

std::wstring wide (const std::string& text)
{
    if (text.empty())
        return {};
    const int length = MultiByteToWideChar (CP_UTF8, 0, text.data(), (int) text.size(), nullptr, 0);
    std::wstring out ((size_t) std::max (0, length), L'\0');
    if (length > 0)
        MultiByteToWideChar (CP_UTF8, 0, text.data(), (int) text.size(), out.data(), length);
    return out;
}

#elif defined (__linux__)

struct NativeCard
{
    GtkWidget* header = nullptr;
    GtkWidget* holder = nullptr;    // an X11 window of its own: the editor's parent
    GtkWidget* bar = nullptr;
    GtkAdjustment* adjustment = nullptr;
    int childX = 0, childY = 0;     // where the editor sits in the holder
    bool retract = false, collapsed = false;
    int shift = 0;                  // the header is drawn this far up (cut at the pane's top)
};

#else

struct NativeCard {};

#endif
} // namespace

struct EditorDock::Card
{
    std::string part, title;
    std::int64_t editor = 0;
    int width = 0, height = 0;      // the editor's, in its pixels
    bool ready = false;             // its editor has been shown: until then the card takes no room
    bool collapsed = false;
    int across = 0;                 // the card's bar, as the user left it
    int shown = 0;                  // where it is now (all the way out while flown out on hover)
    bool hoverOut = false;          // flown all the way out because the pointer is on it
    bool hoverSuppressed = false;   // the bar was used while out: no flying out until the pointer leaves
    int outsideTicks = 0;
    NativeCard ui;
};

/** Where everything goes, in the units the platform places children in (the main window's). */
struct EditorDock::Placed
{
    struct Slot
    {
        bool laid = false;          // its editor is ready and its card not collapsed: it has a bar's range
        int top = 0, height = 0;    // in the stack, from its top
        bool shown = false;         // some of the card is in view
        Rect header;                // at the top of the pane while the card's top is scrolled away; cut to the pane
        int headerShift = 0;        // how much of the header's top is cut off (0 or less): it is drawn this far up
        bool retract = false;       // the header's ">>"
        bool holderShown = false;
        Rect holder;                // the editor's parent: the part of the editor in view, out to the left by the fly
        int childX = 0, childY = 0; // where the editor sits in the holder
        bool across = false;        // the card has a bar
        bool barShown = false;      // ... and it is in view
        Rect bar;
        int content = 0, page = 0, position = 0, range = 0;
    };

    Rect pane;
    bool visible = false;
    bool down = false;              // the stack's bar
    Rect downBar;
    int stackContent = 0, stackPage = 0, stackPosition = 0;
    int cardWidth = 0;
    std::vector<Slot> slots;        // one for each card, in order
};

#if defined (_WIN32)

struct EditorDock::Native
{
    EditorDock& owner;
    HWND main = nullptr, web = nullptr;
    HWND pane = nullptr;        // the dark ground; the headers, the cards' bars and the stack's bar are its children
    HWND downBar = nullptr;
    BarState downState;
    bool updating = false;      // placing: moving windows and setting bars sends messages back
    Placed last;                // what was placed, for the wheel

    static constexpr const wchar_t* className = L"hostage.dock";

    Native (EditorDock& o, cw::AppWindow& window, cw::WebView& view) : owner (o)
    {
        window.setContent (view);
        main = static_cast<HWND> (window.nativeHandle());
        web = static_cast<HWND> (view.nativeHandle());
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
        pane = make (main, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
        if (pane != nullptr)
            downBar = CreateWindowExW (0, L"SCROLLBAR", L"", WS_CHILD | SBS_VERT, 0, 0, 1, 1,
                                       pane, nullptr, GetModuleHandleW (nullptr), nullptr);
    }

    ~Native()
    {
        if (web != nullptr && IsWindow (web))
            SetWindowRgn (web, nullptr, TRUE);
        if (pane != nullptr)
        {
            SetWindowLongPtrW (pane, GWLP_USERDATA, 0);
            DestroyWindow (pane);
        }
    }

    HWND make (HWND parent, DWORD style)
    {
        auto* made = CreateWindowExW (0, className, L"", style, 0, 0, 1, 1, parent, nullptr, GetModuleHandleW (nullptr), nullptr);
        if (made != nullptr)
            SetWindowLongPtrW (made, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (this));
        return made;
    }

    bool ok() const { return pane != nullptr && downBar != nullptr; }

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
    int preferred() const { return scaled (preferredMinimum); }
    int strip() const { return scaled (pageStrip); }
    int bar() const { return scaled (barThickness); }
    int header() const { return scaled (headerHeight); }
    int retract() const { return scaled (retractWidth); }
    bool scrolls() const { return true; }

    /** The pointer, in the main window's client pixels, whichever process's window it is over:
        the editors belong to the worker. */
    bool pointer (int& x, int& y) const
    {
        POINT p {};
        if (! GetCursorPos (&p) || ! ScreenToClient (main, &p))
            return false;
        x = p.x;
        y = p.y;
        return true;
    }

    bool pointerIn (const Rect& a) const
    {
        int x = 0, y = 0;
        return pointer (x, y) && contains (a, x, y);
    }

    /** A mouse button is down: a knob being dragged past the editor's edge keeps it out. */
    bool buttonHeld() const
    {
        return ((GetAsyncKeyState (VK_LBUTTON) | GetAsyncKeyState (VK_RBUTTON) | GetAsyncKeyState (VK_MBUTTON)) & 0x8000) != 0;
    }

    void makeCard (Card& card)
    {
        card.ui.title = wide (card.title);
        card.ui.header = make (pane, WS_CHILD | WS_CLIPSIBLINGS);
        card.ui.bar = CreateWindowExW (0, L"SCROLLBAR", L"", WS_CHILD | SBS_HORZ, 0, 0, 1, 1,
                                       pane, nullptr, GetModuleHandleW (nullptr), nullptr);
        card.ui.holder = make (main, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
    }

    void dropCard (Card& card)
    {
        if (const auto focused = GetFocus(); focused != nullptr && card.ui.holder != nullptr
            && (focused == card.ui.holder || IsChild (card.ui.holder, focused)))
            SetFocus (web);
        for (auto* gone : { card.ui.header, card.ui.holder })
            if (gone != nullptr)
            {
                SetWindowLongPtrW (gone, GWLP_USERDATA, 0);
                DestroyWindow (gone);
            }
        if (card.ui.bar != nullptr)
            DestroyWindow (card.ui.bar);
        card.ui = {};
    }

    std::int64_t handle (Card& card) const
    {
        return static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> (card.ui.holder));
    }

    void fitEditor (Card& card)
    {
        // The worker leaves its window off screen until we place it.
        if (auto child = reinterpret_cast<HWND> (static_cast<std::intptr_t> (card.editor)); IsWindow (child))
            // The window is the worker's. Asked the plain way, the call waits for the worker's UI
            // thread to answer, so a plug-in that has stopped answering stops the host with it.
            // ASYNCWINDOWPOS posts the request and returns.
            SetWindowPos (child, nullptr, 0, 0, card.width, card.height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }

    static void setBar (HWND control, BarState& state, int content, int page, int position)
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
        SetScrollInfo (control, SB_CTL, &info, TRUE);
        state = { true, content, page };
    }

    /** Places a child of the pane at `r` (in the main window's units), or hides it. */
    void inPane (HWND child, bool shown, const Rect& r, const Rect& paneArea)
    {
        if (child == nullptr)
            return;
        if (shown)
            SetWindowPos (child, nullptr, r.x - paneArea.x, r.y - paneArea.y, std::max (1, r.width), std::max (1, r.height),
                          SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        else
            ShowWindow (child, SW_HIDE);
    }

    // The web view's cut-out as last set: its holes, in a window of this size.
    bool cut = false;
    std::vector<Rect> cutHoles;
    int cutWidth = 0, cutHeight = 0;

    static HRGN holes (const std::vector<Rect>& rects)
    {
        HRGN all = CreateRectRgn (0, 0, 0, 0);
        for (const auto& r : rects)
        {
            HRGN one = CreateRectRgn (r.x, r.y, r.x + r.width, r.y + r.height);
            CombineRgn (all, all, one, RGN_OR);
            DeleteObject (one);
        }
        return all;
    }

    static bool sameHoles (const std::vector<Rect>& a, const std::vector<Rect>& b)
    {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (! same (a[i], b[i]))
                return false;
        return true;
    }

    void place (const Placed& p)
    {
        auto& docked = owner.cards;
        last = p;
        if (! p.visible)
        {
            // Focus in the dock (an editor, or the dock itself) would stay on a hidden window and
            // swallow the keys: it goes to the page. Focus anywhere else is left alone.
            if (const auto focused = GetFocus(); focused != nullptr)
            {
                bool ours = focused == pane || IsChild (pane, focused);
                for (const auto& card : docked)
                    ours = ours || focused == card->ui.holder || IsChild (card->ui.holder, focused);
                if (ours)
                    SetFocus (web);
            }
            ShowWindow (pane, SW_HIDE);
            for (const auto& card : docked)
                ShowWindow (card->ui.holder, SW_HIDE);
            if (cut)
                SetWindowRgn (web, nullptr, TRUE);
            cut = false;
            return;
        }
        updating = true;

        // The web view is cut where the pane and the holders are. Setting the cut-out with a full
        // redraw on every scroll step had WebView2, another process, repaint the whole page a
        // little later, its default background showing meanwhile: most likely the white bar seen
        // beside a flying editor. So the cut-out is set only when it changes, without a redraw,
        // and only the strips of the page a holder has just left are asked to paint. A new window
        // size is the one time it is redrawn whole.
        int width = 0, height = 0;
        size (width, height);
        std::vector<Rect> now { p.pane };
        for (const auto& slot : p.slots)
            if (slot.holderShown)
                now.push_back (slot.holder);
        const bool resized = ! cut || width != cutWidth || height != cutHeight;
        const bool reshaped = resized || ! sameHoles (now, cutHoles);
        HRGN rest = nullptr, uncovered = nullptr;
        if (reshaped)
        {
            HRGN cutNow = holes (now);
            rest = CreateRectRgn (0, 0, std::max (width, 1), std::max (height, 1));
            CombineRgn (rest, rest, cutNow, RGN_DIFF);
            if (! resized)
            {
                uncovered = holes (cutHoles);
                if (CombineRgn (uncovered, uncovered, cutNow, RGN_DIFF) == NULLREGION)
                {
                    DeleteObject (uncovered);
                    uncovered = nullptr;
                }
            }
            DeleteObject (cutNow);
            cut = true;
            cutHoles = now;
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

        // The pane, then the holders over it (the main window's children), as one. A holder's old
        // pixels are not copied to its new place: what it holds is an editor, which another
        // process draws, so a copy can carry stale ones across; the editor paints the place itself.
        const auto movePane = [&] (HDWP moves)
        {
            return DeferWindowPos (moves, pane, HWND_TOP, p.pane.x, p.pane.y, p.pane.width, p.pane.height,
                                   SWP_NOACTIVATE | SWP_SHOWWINDOW);
        };
        const auto moveHolder = [&] (HDWP moves, HWND holder, const Placed::Slot& slot)
        {
            if (! slot.holderShown)
                return DeferWindowPos (moves, holder, nullptr, 0, 0, 0, 0,
                                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
            return DeferWindowPos (moves, holder, HWND_TOP, slot.holder.x, slot.holder.y, slot.holder.width, slot.holder.height,
                                   SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS);
        };
        bool moved = false;
        if (HDWP moves = BeginDeferWindowPos ((int) docked.size() + 1); moves != nullptr)
        {
            moves = movePane (moves);
            for (size_t i = 0; moves != nullptr && i < docked.size(); ++i)
                moves = moveHolder (moves, docked[i]->ui.holder, p.slots[i]);
            moved = moves != nullptr && EndDeferWindowPos (moves) != FALSE;
        }
        if (! moved)
        {
            SetWindowPos (pane, HWND_TOP, p.pane.x, p.pane.y, p.pane.width, p.pane.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            for (size_t i = 0; i < docked.size(); ++i)
            {
                const auto& slot = p.slots[i];
                if (slot.holderShown)
                    SetWindowPos (docked[i]->ui.holder, HWND_TOP, slot.holder.x, slot.holder.y, slot.holder.width,
                                  slot.holder.height, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS);
                else
                    ShowWindow (docked[i]->ui.holder, SW_HIDE);
            }
        }

        // The pane's children, in its own units.
        if (p.down)
            setBar (downBar, downState, p.stackContent, p.stackPage, p.stackPosition);
        inPane (downBar, p.down, p.downBar, p.pane);
        for (size_t i = 0; i < docked.size(); ++i)
        {
            auto& ui = docked[i]->ui;
            const auto& slot = p.slots[i];
            if (slot.shown && (ui.retract != slot.retract || ui.collapsed != docked[i]->collapsed || ui.shift != slot.headerShift))
            {
                ui.retract = slot.retract;
                ui.collapsed = docked[i]->collapsed;
                ui.shift = slot.headerShift;
                InvalidateRect (ui.header, nullptr, FALSE);
            }
            inPane (ui.header, slot.shown, slot.header, p.pane);
            if (slot.across)
                setBar (ui.bar, ui.barState, slot.content, slot.page, slot.position);
            inPane (ui.bar, slot.barShown, slot.bar, p.pane);
            if (slot.holderShown)
                if (auto child = GetWindow (ui.holder, GW_CHILD); child != nullptr)
                    SetWindowPos (child, nullptr, slot.childX, slot.childY, 0, 0,
                                  SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS); // the worker's: see fitEditor
        }

        setCut();
        if (uncovered != nullptr)
        {
            // The browser's window is the host's child, in another process: ALLCHILDREN reaches it.
            RedrawWindow (web, nullptr, uncovered, RDW_INVALIDATE | RDW_ALLCHILDREN);
            DeleteObject (uncovered);
        }
        updating = false;
    }

    Card* cardWith (HWND window, bool asHeader, bool asHolder, bool asBar) const
    {
        for (const auto& card : owner.cards)
            if ((asHeader && card->ui.header == window) || (asHolder && card->ui.holder == window)
                || (asBar && card->ui.bar == window))
                return card.get();
        return nullptr;
    }

    /** The card whose header, editor or bar the pointer is over, as last placed. */
    Card* cardUnderPointer (bool& overBar) const
    {
        int x = 0, y = 0;
        overBar = false;
        if (! pointer (x, y))
            return nullptr;
        for (size_t i = 0; i < owner.cards.size() && i < last.slots.size(); ++i)
        {
            const auto& slot = last.slots[i];
            if (slot.barShown && contains (slot.bar, x, y))
            {
                overBar = true;
                return owner.cards[i].get();
            }
            if ((slot.shown && contains (slot.header, x, y)) || (slot.holderShown && contains (slot.holder, x, y)))
                return owner.cards[i].get();
        }
        return nullptr;
    }

    /** Where a scroll bar control's message asks the bar to go; nothing for the end of a drag. */
    static std::optional<int> requested (HWND control, int code)
    {
        SCROLLINFO info { sizeof (info), SIF_ALL };
        GetScrollInfo (control, SB_CTL, &info);
        switch (code)
        {
            case SB_LINEUP:        return info.nPos - lineStep;
            case SB_LINEDOWN:      return info.nPos + lineStep;
            case SB_PAGEUP:        return info.nPos - (int) info.nPage;
            case SB_PAGEDOWN:      return info.nPos + (int) info.nPage;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION: return info.nTrackPos;
            case SB_TOP:           return 0;
            case SB_BOTTOM:        return info.nMax;
            default:               return std::nullopt;
        }
    }

    void paintHeader (HWND window, const Card& card)
    {
        PAINTSTRUCT ps {};
        HDC dc = BeginPaint (window, &ps);
        RECT r {};
        GetClientRect (window, &r);
        const auto fill = [dc] (const Rect& a, COLORREF colour)
        {
            RECT box { a.x, a.y, a.x + a.width, a.y + a.height };
            HBRUSH brush = CreateSolidBrush (colour);
            FillRect (dc, &box, brush);
            DeleteObject (brush);
        };
        const int h = header();
        fill ({ 0, 0, r.right, r.bottom }, RGB (0x17, 0x1a, 0x1d));
        SetViewportOrgEx (dc, 0, card.ui.shift, nullptr);
        fill ({ 0, h - 1, r.right, 1 }, RGB (0x3b, 0x46, 0x52));
        HFONT font = CreateFontW (-MulDiv (9, (int) GetDpiForWindow (window), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        HGDIOBJ before = SelectObject (dc, font);
        SetBkMode (dc, TRANSPARENT);
        SetTextColor (dc, RGB (0xd6, 0xdb, 0xe0));
        const HeaderParts parts (r.right, h, retract(), card.ui.retract);
        const auto text = [dc] (const Rect& a, const wchar_t* words, UINT how)
        {
            RECT box { a.x, a.y, a.x + a.width, a.y + a.height };
            DrawTextW (dc, words, -1, &box, how | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        };
        text (parts.title, card.ui.title.c_str(), DT_LEFT | DT_END_ELLIPSIS);
        const auto button = [&] (const Rect& a, const wchar_t* label)
        {
            const auto face = inset (a, scaled (buttonInset));
            fill (face, RGB (0x23, 0x2a, 0x31));
            text (face, label, DT_CENTER);
        };
        if (parts.retractShown)
            button (parts.retract, L">>");
        button (parts.collapse, card.ui.collapsed ? L"+" : L"-");
        button (parts.close, L"\u00d7");
        SelectObject (dc, before);
        DeleteObject (font);
        EndPaint (window, &ps);
    }

    bool onMessage (HWND window, UINT message, WPARAM w, LPARAM l, LRESULT& result)
    {
        switch (message)
        {
            case WM_PAINT:
                if (auto* card = cardWith (window, true, false, false))
                {
                    paintHeader (window, *card);
                    result = 0;
                    return true;
                }
                return false;
            case WM_ERASEBKGND:
                if (cardWith (window, true, false, false) == nullptr)
                    return false;
                result = 1;     // WM_PAINT fills it all
                return true;
            case WM_LBUTTONUP:
                if (auto* card = cardWith (window, true, false, false))
                {
                    const HeaderParts parts (cardWidth (window), header(), retract(), card->ui.retract);
                    if (const auto b = parts.at ((short) LOWORD (l), (short) HIWORD (l) - card->ui.shift); b != Button::none)
                        owner.clicked (*card, b);
                    result = 0;
                    return true;
                }
                return false;
            default:
                break;
        }
        if (updating)
            return false;
        switch (message)
        {
            case WM_HSCROLL:
                if (auto* card = cardWith (reinterpret_cast<HWND> (l), false, false, true))
                {
                    if (const auto to = requested (card->ui.bar, LOWORD (w)))
                        owner.scrollAcross (*card, *to);
                    result = 0;
                    return true;
                }
                return false;
            case WM_VSCROLL:
                if (reinterpret_cast<HWND> (l) != downBar)
                    return false;
                if (const auto to = requested (downBar, LOWORD (w)))
                    owner.scrollStack (*to);
                result = 0;
                return true;
            case WM_MOUSEWHEEL:
            case WM_MOUSEHWHEEL:
            {
                // A sideways wheel, Shift+wheel, or any wheel over a card's bar: that card's editor
                // across. Otherwise the stack, up and down.
                const int step = GET_WHEEL_DELTA_WPARAM (w) * wheelStep / WHEEL_DELTA;
                bool overBar = false;
                auto* card = cardUnderPointer (overBar);
                if (message == WM_MOUSEHWHEEL)
                {
                    if (card != nullptr)
                        owner.scrollAcross (*card, card->shown + step);
                }
                else if (card != nullptr && (overBar || (GET_KEYSTATE_WPARAM (w) & MK_SHIFT) != 0))
                    owner.scrollAcross (*card, card->shown - step);
                else
                    owner.scrollStack (owner.stackPosition - step);
                result = 0;
                return true;
            }
            default:
                return false;
        }
    }

    static int cardWidth (HWND header)
    {
        RECT r {};
        GetClientRect (header, &r);
        return r.right;
    }
};

namespace
{
LRESULT CALLBACK dockProc (HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (auto* native = reinterpret_cast<EditorDock::Native*> (GetWindowLongPtrW (window, GWLP_USERDATA)))
        if (LRESULT result = 0; native->onMessage (window, message, w, l, result))
            return result;
    return DefWindowProcW (window, message, w, l);
}
} // namespace

#elif defined (__linux__)

struct EditorDock::Native
{
    EditorDock& owner;
    GtkWidget* overlay = nullptr;
    GtkWidget* pane = nullptr;      // the pane's dark ground, under its cards
    GtkWidget* downBar = nullptr;   // the stack's bar
    GtkAdjustment* downAdjustment = nullptr;
    GtkCssProvider* css = nullptr;
    int laidWidth = -1, laidHeight = -1;    // the overlay's size when the owner last placed the dock
    guint relayout = 0;
    bool updating = false;  // placing: setting the bars sends value-changed back

    enum class Part { none, header, holder, bar };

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
        // The old pane's bars were 24 thick, to be easy to grab: the bars are given that room,
        // and their sliders a little more than a theme's thinnest.
        css = gtk_css_provider_new();
        gtk_css_provider_load_from_data (css, "scrollbar.hostage-dock slider { min-width: 12px; min-height: 12px; }", -1, nullptr);
        if (auto* screen = gdk_screen_get_default())
            gtk_style_context_add_provider_for_screen (screen, GTK_STYLE_PROVIDER (css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        downAdjustment = gtk_adjustment_new (0, 0, 1, lineStep, 1, 1);
        pane = gtk_drawing_area_new();
        downBar = gtk_scrollbar_new (GTK_ORIENTATION_VERTICAL, downAdjustment);
        gtk_style_context_add_class (gtk_widget_get_style_context (downBar), "hostage-dock");
        // The ground first, so the cards lie over it.
        for (auto* made : { pane, downBar })
        {
            gtk_widget_set_no_show_all (made, TRUE);   // shown only while an editor is docked
            gtk_overlay_add_overlay (GTK_OVERLAY (overlay), made);
        }
        gtk_widget_add_events (pane, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
        g_signal_connect (pane, "draw", G_CALLBACK (drawGround), nullptr);
        g_signal_connect (pane, "scroll-event", G_CALLBACK (wheel), this);
        g_signal_connect (downAdjustment, "value-changed", G_CALLBACK (downMoved), this);
        g_signal_connect (overlay, "get-child-position", G_CALLBACK (childPosition), this);
        g_signal_connect_after (overlay, "size-allocate", G_CALLBACK (allocated), this);
        window.setContent (overlay);
    }

    ~Native()
    {
        if (relayout != 0)
            g_source_remove (relayout);
        for (gpointer source : { (gpointer) overlay, (gpointer) pane, (gpointer) downAdjustment })
            g_signal_handlers_disconnect_by_data (source, this);
        // The web view stays its maker's: it leaves the overlay, and the dock goes with the overlay.
        if (auto* web = gtk_bin_get_child (GTK_BIN (overlay)))
            gtk_container_remove (GTK_CONTAINER (overlay), web);
        for (auto* gone : { downBar, pane })
            gtk_widget_destroy (gone);
        g_object_unref (overlay);
        if (auto* screen = gdk_screen_get_default())
            gtk_style_context_remove_provider_for_screen (screen, GTK_STYLE_PROVIDER (css));
        g_object_unref (css);
    }

    static gboolean drawGround (GtkWidget* widget, cairo_t* cr, gpointer)
    {
        cairo_set_source_rgb (cr, 24 / 255.0, 24 / 255.0, 27 / 255.0);
        cairo_rectangle (cr, 0, 0, gtk_widget_get_allocated_width (widget), gtk_widget_get_allocated_height (widget));
        cairo_fill (cr);
        return FALSE;
    }

    /** The card `widget` is part of, and which part; its index in the stack. */
    Card* cardOf (GtkWidget* widget, Part& part, size_t& index) const
    {
        for (index = 0; index < owner.cards.size(); ++index)
        {
            const auto& ui = owner.cards[index]->ui;
            part = widget == ui.header ? Part::header : widget == ui.holder ? Part::holder
                 : widget == ui.bar ? Part::bar : Part::none;
            if (part != Part::none)
                return owner.cards[index].get();
        }
        return nullptr;
    }

    Card* cardOf (GtkWidget* widget) const
    {
        Part part = Part::none;
        size_t index = 0;
        return cardOf (widget, part, index);
    }

    // The overlay places the dock's widgets where the owner says, in the overlay's size as it is
    // now, and the page hears the width that came of it. An editor moves inside its holder as the
    // holder moves, so the two go together.
    static gboolean childPosition (GtkOverlay*, GtkWidget* child, GdkRectangle* allocation, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        Part part = Part::none;
        size_t index = 0;
        Card* card = nullptr;
        if (child != self.pane && child != self.downBar)
            if (card = self.cardOf (child, part, index); card == nullptr)
                return FALSE;
        int width = 0, height = 0;
        self.size (width, height);
        const auto p = self.owner.place (width, height);
        Rect a;
        if (child == self.pane)
            a = p.pane;
        else if (child == self.downBar)
            a = p.downBar;
        else if (index < p.slots.size())
        {
            const auto& slot = p.slots[index];
            a = part == Part::header ? slot.header : part == Part::holder ? slot.holder : slot.bar;
            if (part == Part::holder)
            {
                card->ui.childX = slot.childX;
                card->ui.childY = slot.childY;
                self.moveEditor (*card);
            }
        }
        allocation->x = a.x;
        allocation->y = a.y;
        allocation->width = std::max (1, a.width);
        allocation->height = std::max (1, a.height);
        return TRUE;
    }

    // The window's configure-event (the owner's onResized) comes before the overlay has its new
    // size: once it has, the dock is placed again for it.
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

    bool ok() const { return pane != nullptr; }

    void size (int& width, int& height) const
    {
        width = gtk_widget_get_allocated_width (overlay);
        height = gtk_widget_get_allocated_height (overlay);
    }

    // The editor's pixels are the screen's; ours are GTK's, scaled by the window's factor.
    double editorPixelsPerUnit() const { return std::max (1, gtk_widget_get_scale_factor (overlay)); }
    int scale() const { return std::max (1, gtk_widget_get_scale_factor (overlay)); }
    int minimum() const { return minimumWidth; }
    int preferred() const { return preferredMinimum; }
    int strip() const { return pageStrip; }
    int bar() const { return barThickness; }
    int header() const { return headerHeight; }
    int retract() const { return retractWidth; }
    bool scrolls() const { return true; }

    /** Where the pointer is, in the overlay's units, whichever process's window it is over: the
        editors belong to the worker. */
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
        return pointer (x, y, mask) && contains (a, x, y);
    }

    /** A mouse button is down: a knob being dragged past the editor's edge keeps it out. */
    bool buttonHeld() const
    {
        int x = 0, y = 0;
        GdkModifierType mask {};
        return pointer (x, y, mask) && (mask & (GDK_BUTTON1_MASK | GDK_BUTTON2_MASK | GDK_BUTTON3_MASK)) != 0;
    }

    void makeCard (Card& card)
    {
        auto& ui = card.ui;
        ui.header = gtk_drawing_area_new();
        ui.holder = gtk_drawing_area_new();
        ui.adjustment = gtk_adjustment_new (0, 0, 1, lineStep, 1, 1);
        ui.bar = gtk_scrollbar_new (GTK_ORIENTATION_HORIZONTAL, ui.adjustment);
        gtk_style_context_add_class (gtk_widget_get_style_context (ui.bar), "hostage-dock");
        for (auto* made : { ui.header, ui.holder, ui.bar })
        {
            gtk_widget_set_no_show_all (made, TRUE);
            gtk_overlay_add_overlay (GTK_OVERLAY (overlay), made);
        }
        gtk_widget_add_events (ui.header, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK
                                          | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
        gtk_widget_add_events (ui.holder, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
        g_signal_connect (ui.header, "draw", G_CALLBACK (drawHeader), this);
        g_signal_connect (ui.header, "button-release-event", G_CALLBACK (released), this);
        g_signal_connect (ui.header, "scroll-event", G_CALLBACK (wheel), this);
        g_signal_connect (ui.holder, "draw", G_CALLBACK (drawGround), nullptr);
        g_signal_connect (ui.holder, "scroll-event", G_CALLBACK (wheel), this);
        g_signal_connect (ui.adjustment, "value-changed", G_CALLBACK (acrossMoved), this);
    }

    void dropCard (Card& card)
    {
        auto& ui = card.ui;
        if (ui.header == nullptr)
            return;
        for (gpointer source : { (gpointer) ui.header, (gpointer) ui.holder, (gpointer) ui.adjustment })
            g_signal_handlers_disconnect_by_data (source, this);
        for (auto* gone : { ui.bar, ui.holder, ui.header })
            gtk_widget_destroy (gone);
        ui = {};
    }

    std::int64_t handle (Card& card) const
    {
        gtk_widget_realize (card.ui.holder);
        auto* gdkWindow = gtk_widget_get_window (card.ui.holder);
        if (gdkWindow == nullptr || ! GDK_IS_X11_WINDOW (gdkWindow) || ! gdk_window_ensure_native (gdkWindow))
            return 0;
        // Another process will look for this window on its own connection: make sure the server has it.
        gdk_display_sync (gtk_widget_get_display (card.ui.holder));
        return static_cast<std::int64_t> (gdk_x11_window_get_xid (gdkWindow));
    }

    // The worker made its window at the holder's top left, at the editor's size.
    void fitEditor (Card&) {}

    /** An editor is another process's window: it is moved inside its holder by its id. */
    void moveEditor (const Card& card)
    {
        auto* display = gtk_widget_get_display (overlay);
        if (card.editor == 0 || ! GDK_IS_X11_DISPLAY (display))
            return;
        auto* x = GDK_DISPLAY_XDISPLAY (display);
        gdk_x11_display_error_trap_push (display);   // the worker's window may be gone
        XMoveWindow (x, static_cast<::Window> (card.editor), card.ui.childX * scale(), card.ui.childY * scale());
        XFlush (x);
        gdk_x11_display_error_trap_pop_ignored (display);
    }

    void place (const Placed& p)
    {
        size (laidWidth, laidHeight);
        auto& docked = owner.cards;
        if (! p.visible)
        {
            for (auto* hidden : { downBar, pane })
                gtk_widget_set_visible (hidden, FALSE);
            for (const auto& card : docked)
                for (auto* hidden : { card->ui.bar, card->ui.holder, card->ui.header })
                    gtk_widget_set_visible (hidden, FALSE);
            return;
        }
        updating = true;
        // The ground lies under the rest. An overlay's child shown later is not always drawn over
        // one shown before (the stack's bar was drawn under the ground), so each is raised as it
        // is shown.
        show (pane, true);
        show (downBar, p.down);
        if (p.down)
            gtk_adjustment_configure (downAdjustment, p.stackPosition, 0, p.stackContent, lineStep, p.stackPage, p.stackPage);
        for (size_t i = 0; i < docked.size(); ++i)
        {
            auto& card = *docked[i];
            auto& ui = card.ui;
            const auto& slot = p.slots[i];
            show (ui.header, slot.shown);
            show (ui.holder, slot.holderShown);
            show (ui.bar, slot.barShown);
            if (slot.across)
                gtk_adjustment_configure (ui.adjustment, slot.position, 0, slot.content, lineStep, slot.page, slot.page);
            if (ui.retract != slot.retract || ui.collapsed != card.collapsed || ui.shift != slot.headerShift)
            {
                ui.retract = slot.retract;
                ui.collapsed = card.collapsed;
                ui.shift = slot.headerShift;
                gtk_widget_queue_draw (ui.header);
            }
            ui.childX = slot.childX;
            ui.childY = slot.childY;
            if (slot.holderShown)
                moveEditor (card);
        }
        // Only the overlay's children move: its own size and the web view's stay.
        gtk_widget_queue_allocate (overlay);
        updating = false;
    }

    /** Shows or hides one of the overlay's children; one shown is raised over the others (the
        overlay gives each child a window of its own, inside the overlay's). */
    void show (GtkWidget* widget, bool shown)
    {
        if (shown == (gtk_widget_get_visible (widget) != FALSE))
            return;
        gtk_widget_set_visible (widget, shown ? TRUE : FALSE);
        if (! shown)
            return;
        if (auto* own = overlayWindow (widget))
        {
            gdk_window_ensure_native (own);
            gdk_window_raise (own);
        }
    }

    /** The window the overlay made for its child `widget`: the editors' holders must be X11
        windows of their own, and the dock's other widgets are too, so that all of them stack as
        X11 windows do. (Mixed with windows GDK draws itself, the bars were drawn under the
        ground.) */
    GdkWindow* overlayWindow (GtkWidget* widget) const
    {
        auto* top = gtk_widget_get_window (overlay);
        auto* own = gtk_widget_get_window (widget);
        while (own != nullptr && top != nullptr && gdk_window_get_parent (own) != top)
            own = gdk_window_get_parent (own);
        return own != top ? own : nullptr;
    }

    static void text (GtkWidget* widget, cairo_t* cr, const Rect& a, const char* words, bool centred)
    {
        auto* layout = gtk_widget_create_pango_layout (widget, words);
        pango_layout_set_width (layout, std::max (1, a.width) * PANGO_SCALE);
        pango_layout_set_ellipsize (layout, PANGO_ELLIPSIZE_END);
        pango_layout_set_alignment (layout, centred ? PANGO_ALIGN_CENTER : PANGO_ALIGN_LEFT);
        int w = 0, h = 0;
        pango_layout_get_pixel_size (layout, &w, &h);
        cairo_set_source_rgb (cr, 0xd6 / 255.0, 0xdb / 255.0, 0xe0 / 255.0);
        cairo_move_to (cr, a.x, a.y + (a.height - h) / 2.0);
        pango_cairo_show_layout (cr, layout);
        g_object_unref (layout);
    }

    static gboolean drawHeader (GtkWidget* widget, cairo_t* cr, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        const auto* card = self.cardOf (widget);
        if (card == nullptr)
            return FALSE;
        const int width = gtk_widget_get_allocated_width (widget), h = self.header();
        const auto fill = [cr] (const Rect& a, int r, int g, int b)
        {
            cairo_set_source_rgb (cr, r / 255.0, g / 255.0, b / 255.0);
            cairo_rectangle (cr, a.x, a.y, a.width, a.height);
            cairo_fill (cr);
        };
        fill ({ 0, 0, width, gtk_widget_get_allocated_height (widget) }, 0x17, 0x1a, 0x1d);
        cairo_translate (cr, 0, card->ui.shift);
        fill ({ 0, h - 1, width, 1 }, 0x3b, 0x46, 0x52);
        const HeaderParts parts (width, h, self.retract(), card->ui.retract);
        text (widget, cr, parts.title, card->title.c_str(), false);
        const auto button = [&] (const Rect& a, const char* label)
        {
            const auto face = inset (a, buttonInset);
            fill (face, 0x23, 0x2a, 0x31);
            text (widget, cr, face, label, true);
        };
        if (parts.retractShown)
            button (parts.retract, ">>");
        button (parts.collapse, card->ui.collapsed ? "+" : "-");
        button (parts.close, "\xc3\x97");
        return TRUE;
    }

    static gboolean released (GtkWidget* widget, GdkEventButton* event, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        auto* card = self.cardOf (widget);
        if (card == nullptr || event->button != 1)
            return FALSE;
        const HeaderParts parts (gtk_widget_get_allocated_width (widget), self.header(), self.retract(), card->ui.retract);
        if (const auto b = parts.at ((int) event->x, (int) event->y - card->ui.shift); b != Button::none)
            self.owner.clicked (*card, b);
        return TRUE;
    }

    static void downMoved (GtkAdjustment* adjustment, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        if (! self.updating)
            self.owner.scrollStack ((int) std::lround (gtk_adjustment_get_value (adjustment)));
    }

    static void acrossMoved (GtkAdjustment* adjustment, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        if (self.updating)
            return;
        for (const auto& card : self.owner.cards)
            if (card->ui.adjustment == adjustment)
            {
                self.owner.scrollAcross (*card, (int) std::lround (gtk_adjustment_get_value (adjustment)));
                return;
            }
    }

    // Over a header or an editor's holder: Shift+wheel or a sideways wheel slides that editor, a
    // wheel scrolls the stack; over the ground, the stack. (The bars take the wheel themselves.)
    static gboolean wheel (GtkWidget* widget, GdkEventScroll* event, gpointer data)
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
        if (auto* card = self.cardOf (widget); card != nullptr)
            if (const int step = (int) std::lround (dx * wheelStep); step != 0)
                self.owner.scrollAcross (*card, card->shown + step);
        if (const int step = (int) std::lround (dy * wheelStep); step != 0)
            self.owner.scrollStack (self.owner.stackPosition + step);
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
    int preferred() const { return preferredMinimum; }
    int strip() const { return pageStrip; }
    int bar() const { return 0; }
    int header() const { return headerHeight; }
    int retract() const { return retractWidth; }
    bool scrolls() const { return false; }
    bool pointerIn (const Rect&) const { return false; }
    bool buttonHeld() const { return false; }
    void makeCard (Card&) {}
    void dropCard (Card&) {}
    std::int64_t handle (Card&) const { return 0; }
    void fitEditor (Card&) {}
    void place (const Placed&) {}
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
    hover.clear();
    for (auto& card : cards)
        native->dropCard (*card);
    cards.clear();
}

bool EditorDock::available() const { return native != nullptr && native->ok(); }

EditorDock::Card* EditorDock::find (const std::string& partId) const
{
    for (const auto& card : cards)
        if (card->part == partId)
            return card.get();
    return nullptr;
}

bool EditorDock::anyShown() const
{
    return std::any_of (cards.begin(), cards.end(), [] (const auto& card) { return card->ready; });
}

std::int64_t EditorDock::embeddingHandle (const std::string& partId, const std::string& title)
{
    if (! available())
        return 0;
    auto* card = find (partId);
    if (card == nullptr)
    {
        auto made = std::make_unique<Card>();
        made->part = partId;
        made->title = title;
        if (const auto found = kept.find (partId); found != kept.end())
        {
            made->across = found->second.across;
            made->collapsed = found->second.collapsed;
        }
        native->makeCard (*made);
        card = made.get();
        cards.push_back (std::move (made));
    }
    return native->handle (*card);
}

void EditorDock::showEditor (const std::string& partId, std::int64_t editorHandle, int width, int height)
{
    auto* card = find (partId);
    if (card == nullptr)
        return;
    const bool first = ! card->ready;
    card->editor = editorHandle;
    card->width = width;
    card->height = height;
    card->ready = true;
    if (available())
        native->fitEditor (*card);
    if (first)
    {
        // A new editor must not appear silently below the fold: the stack is scrolled to its foot.
        scrollTarget = partId;
        scrollToFoot = true;
    }
    watchHover();
    layout();
}

void EditorDock::close (const std::string& partId)
{
    const auto found = std::find_if (cards.begin(), cards.end(), [&] (const auto& card) { return card->part == partId; });
    if (found == cards.end())
        return;
    auto& card = **found;
    if (card.ready)
        kept[partId] = { card.across, card.collapsed };     // across is the user's, also while flown out on hover
    if (available())
        native->dropCard (card);
    cards.erase (found);
    if (scrollTarget == partId)
        scrollTarget.clear();
    watchHover();
    layout();
}

void EditorDock::forget (const std::string& partId)
{
    kept.erase (partId);
}

void EditorDock::reveal (const std::string& partId)
{
    hiddenByPage = false;
    if (auto* card = find (partId); card != nullptr && card->ready)
    {
        scrollTarget = partId;
        scrollToFoot = false;
    }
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
        for (auto& card : cards)
            card->hoverOut = card->hoverSuppressed = false;
    watchHover();
    layout();
}

void EditorDock::scrollStack (int position)
{
    stackPosition = std::max (0, position);
    layout();
}

void EditorDock::scrollAcross (Card& card, int position)
{
    // The bar used while flown out on hover: it is the user's from here, until the pointer leaves.
    if (card.hoverOut)
    {
        card.hoverOut = false;
        card.hoverSuppressed = true;
    }
    card.across = std::max (0, position);
    layout();
}

void EditorDock::clicked (Card& card, Button button)
{
    switch (button)
    {
        case Button::retract:
            // Back into the pane; the pointer is on the card, so hovering does not take it out again
            // until the pointer has left.
            card.hoverSuppressed = card.hoverSuppressed || card.hoverOut || hoverFlyOut;
            card.hoverOut = false;
            card.across = 0;
            layout();
            break;
        case Button::collapse:
            card.collapsed = ! card.collapsed;
            card.hoverOut = false;
            layout();
            break;
        case Button::close:
            // The service decides (EditorWindows posts it, so the card is not destroyed under this click).
            if (onCloseRequested != nullptr)
                onCloseRequested (std::string (card.part));
            break;
        case Button::none:
            break;
    }
}

/** The pointer is watched (polled: the editors are another process's windows) only while an
    editor is docked and the page asked for flying out on hover. */
void EditorDock::watchHover()
{
    if (available() && hoverFlyOut && anyShown() && native->scrolls())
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
    bool changed = false;
    for (size_t i = 0; i < cards.size() && i < p.slots.size(); ++i)
    {
        auto& card = *cards[i];
        const auto& slot = p.slots[i];
        if (! p.visible || ! slot.shown || slot.range <= 0)
        {
            card.hoverSuppressed = false;
            changed = changed || card.hoverOut;
            card.hoverOut = false;
            continue;
        }
        const bool in = native->pointerIn (slot.header) || (slot.holderShown && native->pointerIn (slot.holder))
                     || (slot.barShown && native->pointerIn (slot.bar));
        if (! card.hoverOut)
        {
            if (! in)
                card.hoverSuppressed = false;
            else if (! card.hoverSuppressed)
            {
                card.hoverOut = true;
                card.outsideTicks = 0;
                changed = true;
            }
            continue;
        }
        // Out: it stays while the pointer is on it, or a button is held (a knob dragged past its edge).
        if (in || native->buttonHeld())
        {
            card.outsideTicks = 0;
            continue;
        }
        if (++card.outsideTicks >= ticksBeforeFlyingIn)
        {
            card.hoverOut = false;
            changed = true;
        }
    }
    if (changed)
        layout();
}

EditorDock::Placed EditorDock::place (int width, int height)
{
    const double perUnit = native->editorPixelsPerUnit();
    const bool scrolls = native->scrolls();
    const int bar = native->bar(), header = native->header();

    struct Size { int wide = 0, tall = 0; };
    std::vector<Size> sizes;
    int widest = 0;
    for (const auto& card : cards)
    {
        Size s { (int) std::ceil (card->width / perUnit), (int) std::ceil (card->height / perUnit) };
        sizes.push_back (s);
        if (card->ready)
            widest = std::max (widest, s.wide);
    }

    // The old pane's width: the widest editor, the stack's bar and its border, at least 320.
    Placed p;
    p.pane = dockArea (width, height, std::max (native->preferred(), widest + bar + 2), native->minimum(), topFraction);
    p.slots.resize (cards.size());
    const auto cardHeight = [&] (size_t i, int cardWidth)
    {
        if (! cards[i]->ready)
            return 0;
        if (cards[i]->collapsed)
            return header;
        return header + sizes[i].tall + (scrolls && sizes[i].wide > cardWidth ? bar : 0);
    };

    // The stack's bar takes width from the cards, which can give one a bar of its own: two passes
    // settle it.
    int total = 0;
    p.cardWidth = p.pane.width;
    for (int pass = 0; pass < 2; ++pass)
    {
        total = 0;
        for (size_t i = 0; i < cards.size(); ++i)
            total += cardHeight (i, p.cardWidth);
        p.down = scrolls && total > p.pane.height;
        const int next = std::max (1, p.pane.width - (p.down ? bar : 0));
        if (next == p.cardWidth)
            break;
        p.cardWidth = next;
    }
    total = 0;
    for (size_t i = 0; i < cards.size(); ++i)
        total += cardHeight (i, p.cardWidth);

    p.visible = anyShown() && ! hiddenByPage && p.pane.height > 0 && width > 0;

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

    p.downBar = { p.pane.x + p.pane.width - bar, p.pane.y, bar, p.pane.height };
    p.stackContent = total;
    p.stackPage = p.pane.height;
    p.stackPosition = p.down ? std::clamp (stackPosition, 0, std::max (0, total - p.pane.height)) : 0;

    const int viewTop = p.pane.y, viewBottom = p.pane.y + p.pane.height;
    int top = 0;
    for (size_t i = 0; i < cards.size(); ++i)
    {
        const auto& card = *cards[i];
        const auto& s = sizes[i];
        auto& slot = p.slots[i];
        slot.top = top;
        slot.height = cardHeight (i, p.cardWidth);
        top += slot.height;
        if (slot.height == 0 || ! p.visible)
            continue;

        // A card's bar slides its editor out over the page, as far as the strip allows; what is
        // left slides the editor inside its holder.
        slot.laid = ! card.collapsed;
        if (slot.laid)
        {
            slot.across = scrolls && s.wide > p.cardWidth;
            slot.page = p.cardWidth;
            slot.content = s.wide;
            slot.range = slot.across ? s.wide - p.cardWidth : 0;
            slot.position = card.hoverOut ? slot.range : std::clamp (card.across, 0, slot.range);
            slot.retract = slot.across;
        }

        const int cardTop = p.pane.y - p.stackPosition + slot.top, cardBottom = cardTop + slot.height;
        if (cardBottom <= viewTop || cardTop >= viewBottom)
            continue;
        slot.shown = true;
        // The header stays at the top of the pane while the rest of its card is scrolled up under it.
        // Pushed up by the card's foot as that goes, the header is cut at the pane's top.
        const int headerTop = std::clamp (viewTop, cardTop, cardBottom - header);
        const int headerFrom = std::max (headerTop, viewTop), headerTo = std::min (headerTop + header, viewBottom);
        slot.header = { p.pane.x, headerFrom, p.cardWidth, headerTo - headerFrom };
        slot.headerShift = headerTop - headerFrom;
        if (! slot.laid)
            continue;
        const int editorTop = cardTop + header;
        const int from = std::max (editorTop, headerTop + header), to = std::min (editorTop + s.tall, viewBottom);
        const int fly = std::min (slot.position, std::max (0, p.pane.x - native->strip()));
        if (to > from)
        {
            slot.holderShown = true;
            slot.holder = { p.pane.x - fly, from, p.cardWidth + fly, to - from };
            slot.childX = -(slot.position - fly);
            slot.childY = editorTop - from;
        }
        if (slot.across)
        {
            slot.bar = { p.pane.x, editorTop + s.tall, p.cardWidth, bar };
            slot.barShown = slot.bar.y >= headerTop + header && slot.bar.y + bar <= viewBottom;
        }
    }
    return p;
}

void EditorDock::layout()
{
    if (! available())
        return;
    int width = 0, height = 0;
    native->size (width, height);
    auto p = place (width, height);
    if (p.visible && (scrollToFoot || ! scrollTarget.empty()))
    {
        // A new card: the stack's foot; an editor asked for again: its card's top.
        if (scrollToFoot)
            stackPosition = p.stackContent;
        else
            for (size_t i = 0; i < cards.size(); ++i)
                if (cards[i]->part == scrollTarget)
                    stackPosition = p.slots[i].top;
        scrollTarget.clear();
        scrollToFoot = false;
        p = place (width, height);
    }
    if (p.visible)
        stackPosition = p.stackPosition;   // kept inside the range as it is now
    for (size_t i = 0; i < cards.size(); ++i)
    {
        auto& card = *cards[i];
        const auto& slot = p.slots[i];
        if (! slot.laid)
            continue;
        if (! card.hoverOut)
            card.across = slot.position;
        card.shown = slot.position;
    }
    native->place (p);
}

} // namespace conspire::host
