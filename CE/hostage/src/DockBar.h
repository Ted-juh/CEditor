#pragma once

// DockBar — the editor dock's scroll bar on Windows, drawn by us. Windows' own scroll bar control
// is always light, whatever the window around it: a pale thumb on a white track, beside plug-ins
// that are often white too, was very hard to see, and a card's bar is what slides its editor out.
//
// It is a child window that tells its parent as the control does: WM_HSCROLL or WM_VSCROLL with
// SB_THUMBTRACK while its thumb is dragged, SB_PAGEUP or SB_PAGEDOWN for a press beside the thumb
// (repeated while held), and the window in lParam. The parent asks at() where it should go, and
// places it with set(). The wheel is left to the parent.

#if defined (_WIN32)

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <memory>
#include <optional>

namespace conspire::host
{

class DockBar
{
public:
    /** A bar in `parent`, hidden; it goes with its window. */
    static HWND make (HWND parent, bool vertical)
    {
        static const bool registered = []
        {
            WNDCLASSEXW c {};
            c.cbSize = sizeof (c);
            c.lpfnWndProc = proc;
            c.hInstance = GetModuleHandleW (nullptr);
            c.hCursor = LoadCursorW (nullptr, reinterpret_cast<LPCWSTR> (IDC_ARROW));
            c.lpszClassName = className;
            return RegisterClassExW (&c) != 0;
        }();
        (void) registered;
        auto bar = std::make_unique<DockBar>();
        bar->vertical = vertical;
        auto* window = CreateWindowExW (0, className, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                                        parent, nullptr, GetModuleHandleW (nullptr), nullptr);
        if (window != nullptr)
            SetWindowLongPtrW (window, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (bar.release()));
        return window;
    }

    /** `page` of `content` is seen, from `position`. */
    static void set (HWND window, int content, int page, int position)
    {
        auto* bar = of (window);
        if (bar == nullptr)
            return;
        content = std::max (0, content);
        page = std::max (1, page);
        position = std::clamp (position, 0, std::max (0, content - page));
        if (bar->content == content && bar->page == page && bar->position == position)
            return;
        bar->content = content;
        bar->page = page;
        bar->position = position;
        InvalidateRect (window, nullptr, FALSE);
    }

    /** Where the bar asks to go with a message's `code`; nothing for one that asks nothing. */
    static std::optional<int> at (HWND window, int code)
    {
        const auto* bar = of (window);
        if (bar == nullptr)
            return std::nullopt;
        switch (code)
        {
            case SB_PAGEUP:     return bar->position - bar->page;
            case SB_PAGEDOWN:   return bar->position + bar->page;
            case SB_THUMBTRACK: return bar->asked;
            default:            return std::nullopt;
        }
    }

private:
    static constexpr const wchar_t* className = L"hostage.dock.bar";
    static constexpr UINT_PTR repeatTimer = 1;

    bool vertical = false, over = false, dragging = false, paging = false;
    int content = 0, page = 1, position = 0;
    int asked = 0;                      // where the drag wants to be
    int grabbedAt = 0, grabbedFrom = 0; // the pointer, and the position, when the thumb was taken

    struct Thumb { int start = 0, length = 0, travel = 0; };

    static DockBar* of (HWND window)
    {
        return window == nullptr ? nullptr : reinterpret_cast<DockBar*> (GetWindowLongPtrW (window, GWLP_USERDATA));
    }

    static int scaled (HWND window, int logical) { return MulDiv (logical, (int) GetDpiForWindow (window), 96); }

    int along (LPARAM l) const { return vertical ? (short) HIWORD (l) : (short) LOWORD (l); }
    int range() const { return std::max (0, content - page); }

    Thumb thumb (HWND window) const
    {
        RECT r {};
        GetClientRect (window, &r);
        const int end = scaled (window, 3);
        const int track = std::max (1, (int) (vertical ? r.bottom : r.right) - 2 * end);
        Thumb t;
        t.length = content <= 0 ? track : MulDiv (track, std::min (page, content), content);
        t.length = std::clamp (t.length, std::min (track, scaled (window, 40)), track);
        t.travel = track - t.length;
        t.start = end + (range() > 0 ? MulDiv (t.travel, position, range()) : 0);
        return t;
    }

    void tell (HWND window, int code) const
    {
        SendMessageW (GetParent (window), vertical ? WM_VSCROLL : WM_HSCROLL, MAKEWPARAM (code, 0), reinterpret_cast<LPARAM> (window));
    }

    void paint (HWND window) const
    {
        PAINTSTRUCT ps {};
        HDC screen = BeginPaint (window, &ps);
        RECT r {};
        GetClientRect (window, &r);
        // Drawn beside the screen first: the thumb is redrawn at every step of a drag.
        HDC dc = CreateCompatibleDC (screen);
        HBITMAP bitmap = CreateCompatibleBitmap (screen, std::max (1L, r.right), std::max (1L, r.bottom));
        HGDIOBJ oldBitmap = SelectObject (dc, bitmap);
        const auto fill = [dc] (const RECT& box, COLORREF colour)
        {
            HBRUSH brush = CreateSolidBrush (colour);
            FillRect (dc, &box, brush);
            DeleteObject (brush);
        };
        fill (r, RGB (0x23, 0x2a, 0x31));
        // An edge against the editor above it or beside it, which may be any colour.
        const int line = std::max (1, scaled (window, 1));
        fill (vertical ? RECT { 0, 0, line, r.bottom } : RECT { 0, 0, r.right, line }, RGB (0x0c, 0x0e, 0x10));

        const auto t = thumb (window);
        const int side = scaled (window, 4), round = scaled (window, 6);
        const RECT face = vertical ? RECT { side, t.start, r.right - side + line, t.start + t.length }
                                   : RECT { t.start, side, t.start + t.length, r.bottom - side + line };
        const COLORREF colour = dragging ? RGB (0x9c, 0xce, 0xf6) : over ? RGB (0x79, 0xb9, 0xee) : RGB (0x5b, 0x9b, 0xd5);
        HBRUSH brush = CreateSolidBrush (colour);
        HPEN pen = CreatePen (PS_SOLID, 1, colour);
        HGDIOBJ oldBrush = SelectObject (dc, brush), oldPen = SelectObject (dc, pen);
        RoundRect (dc, face.left, face.top, face.right, face.bottom, round, round);
        SelectObject (dc, oldBrush);
        SelectObject (dc, oldPen);
        DeleteObject (brush);
        DeleteObject (pen);
        // Three lines across its middle: the place to take it.
        const int middle = t.start + t.length / 2, gap = scaled (window, 4), in = scaled (window, 4);
        for (int k = -1; k <= 1; ++k)
        {
            const int m = middle + k * gap;
            fill (vertical ? RECT { face.left + in, m, face.right - in, m + line } : RECT { m, face.top + in, m + line, face.bottom - in },
                  RGB (0x17, 0x2b, 0x3c));
        }

        BitBlt (screen, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
        SelectObject (dc, oldBitmap);
        DeleteObject (bitmap);
        DeleteDC (dc);
        EndPaint (window, &ps);
    }

    /** A page towards the pointer, while it is beside the thumb. */
    void pageTowards (HWND window)
    {
        POINT p {};
        if (! GetCursorPos (&p) || ! ScreenToClient (window, &p))
            return;
        const int where = vertical ? p.y : p.x;
        const auto t = thumb (window);
        if (where < t.start)
            tell (window, SB_PAGEUP);
        else if (where >= t.start + t.length)
            tell (window, SB_PAGEDOWN);
    }

    void letGo (HWND window)
    {
        KillTimer (window, repeatTimer);
        dragging = paging = false;
        InvalidateRect (window, nullptr, FALSE);
    }

    static LRESULT CALLBACK proc (HWND window, UINT message, WPARAM w, LPARAM l)
    {
        auto* bar = of (window);
        if (bar == nullptr)
            return DefWindowProcW (window, message, w, l);
        switch (message)
        {
            case WM_PAINT:
                bar->paint (window);
                return 0;
            case WM_ERASEBKGND:
                return 1;       // WM_PAINT fills it all
            case WM_SIZE:
                InvalidateRect (window, nullptr, FALSE);
                return 0;
            case WM_LBUTTONDOWN:
            case WM_LBUTTONDBLCLK:
            {
                const int where = bar->along (l);
                const auto t = bar->thumb (window);
                SetCapture (window);
                if (where >= t.start && where < t.start + t.length)
                {
                    bar->dragging = true;
                    bar->grabbedAt = where;
                    bar->grabbedFrom = bar->position;
                    InvalidateRect (window, nullptr, FALSE);
                }
                else
                {
                    bar->paging = true;
                    SetTimer (window, repeatTimer, 300, nullptr);
                    bar->pageTowards (window);
                }
                return 0;
            }
            case WM_TIMER:
                if (w == repeatTimer && bar->paging)
                {
                    SetTimer (window, repeatTimer, 60, nullptr);
                    bar->pageTowards (window);
                }
                return 0;
            case WM_MOUSEMOVE:
                if (! bar->over)
                {
                    bar->over = true;
                    TRACKMOUSEEVENT track { sizeof (track), TME_LEAVE, window, 0 };
                    TrackMouseEvent (&track);
                    InvalidateRect (window, nullptr, FALSE);
                }
                if (bar->dragging)
                    if (const auto t = bar->thumb (window); t.travel > 0)
                    {
                        const int to = std::clamp (bar->grabbedFrom + MulDiv (bar->along (l) - bar->grabbedAt, bar->range(), t.travel),
                                                   0, bar->range());
                        if (to != bar->position)
                        {
                            bar->asked = to;
                            bar->tell (window, SB_THUMBTRACK);
                        }
                    }
                return 0;
            case WM_MOUSELEAVE:
                bar->over = false;
                InvalidateRect (window, nullptr, FALSE);
                return 0;
            case WM_LBUTTONUP:
                if (GetCapture() == window)
                    ReleaseCapture();       // WM_CAPTURECHANGED lets go
                return 0;
            case WM_CAPTURECHANGED:
                bar->letGo (window);
                return 0;
            case WM_NCDESTROY:
                SetWindowLongPtrW (window, GWLP_USERDATA, 0);
                delete bar;
                return DefWindowProcW (window, message, w, l);
            default:
                return DefWindowProcW (window, message, w, l);      // the wheel goes to the parent
        }
    }
};

} // namespace conspire::host

#endif
