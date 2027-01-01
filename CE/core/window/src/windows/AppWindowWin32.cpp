// cw::AppWindow on Windows: a Win32 top-level window, per-monitor DPI aware (cw::initialise makes the
// process so). Sizes in and out are logical (96 dpi), turned into the window's own pixels.

#include "cw/AppWindow.h"
#include "cw/WebView.h"
#include "Win32.h"

#include <algorithm>

namespace cw
{

namespace
{
const wchar_t* const className = L"cw.window";
constexpr DWORD resizableStyle = WS_OVERLAPPEDWINDOW;
constexpr DWORD fixedStyle = WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
} // namespace

struct AppWindow::Impl
{
    AppWindow& owner;
    HWND window = nullptr;
    HWND content = nullptr;
    int minWidth = 0, minHeight = 0;

    explicit Impl (AppWindow& o) : owner (o) {}

    double scale() const { return win32::scaleFor (window); }

    // The frame around an inside of `width` by `height` pixels.
    SIZE outerSize (int width, int height) const
    {
        RECT r { 0, 0, width, height };
        AdjustWindowRectExForDpi (&r, static_cast<DWORD> (GetWindowLongPtrW (window, GWL_STYLE)), FALSE,
                                  static_cast<DWORD> (GetWindowLongPtrW (window, GWL_EXSTYLE)), GetDpiForWindow (window));
        return { r.right - r.left, r.bottom - r.top };
    }

    void fillWithChildren (int width, int height)
    {
        if (content != nullptr)
        {
            MoveWindow (content, 0, 0, width, height, TRUE);
            return;
        }
        // No content of ours: a child another process put here (a plug-in's editor) fills it.
        for (HWND child = GetWindow (window, GW_CHILD); child != nullptr; child = GetWindow (child, GW_HWNDNEXT))
            MoveWindow (child, 0, 0, width, height, TRUE);
    }

    static LRESULT CALLBACK proc (HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            auto* create = reinterpret_cast<CREATESTRUCTW*> (lParam);
            SetWindowLongPtrW (hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (create->lpCreateParams));
            static_cast<Impl*> (create->lpCreateParams)->window = hwnd;
        }
        auto* self = reinterpret_cast<Impl*> (GetWindowLongPtrW (hwnd, GWLP_USERDATA));
        if (self == nullptr)
            return DefWindowProcW (hwnd, message, wParam, lParam);

        switch (message)
        {
            case WM_CLOSE:
                // Only asked: the window stays until the program destroys it.
                if (self->owner.onCloseRequested)
                    self->owner.onCloseRequested();
                return 0;

            case WM_QUERYENDSESSION:
                return TRUE;   // never block the end of the session; the save happens below

            case WM_ENDSESSION:
                // The session ends once this returns: anything to keep is saved now, here.
                if (wParam != FALSE && self->owner.onSessionEnding)
                {
                    auto ending = std::move (self->owner.onSessionEnding);
                    ending();
                }
                return 0;

            case WM_SIZE:
            {
                const int width = LOWORD (lParam), height = HIWORD (lParam);
                self->fillWithChildren (width, height);
                if (wParam != SIZE_MINIMIZED && self->owner.onResized)
                    self->owner.onResized (win32::toLogical (width, self->scale()), win32::toLogical (height, self->scale()));
                return 0;
            }

            case WM_MOVE:
                if (self->content != nullptr)
                    PostMessageW (self->content, win32::parentMovedMessage(), 0, 0);
                break;

            case WM_GETMINMAXINFO:
                if (self->minWidth > 0 || self->minHeight > 0)
                {
                    const auto s = self->scale();
                    const auto outer = self->outerSize (win32::toPixels (self->minWidth, s), win32::toPixels (self->minHeight, s));
                    auto* info = reinterpret_cast<MINMAXINFO*> (lParam);
                    info->ptMinTrackSize.x = outer.cx;
                    info->ptMinTrackSize.y = outer.cy;
                }
                return 0;

            case WM_DPICHANGED:
            {
                const auto* suggested = reinterpret_cast<const RECT*> (lParam);
                SetWindowPos (hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                              suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }

            case WM_SETFOCUS:
                if (self->content != nullptr)
                    SetFocus (self->content);
                return 0;

            case WM_ERASEBKGND:
                if (self->content != nullptr)
                    return 1;   // the content covers it all
                break;

            default:
                break;
        }
        return DefWindowProcW (hwnd, message, wParam, lParam);
    }
};

AppWindow::AppWindow (Bounds bounds) : impl (std::make_unique<Impl> (*this))
{
    static const bool registered = []
    {
        WNDCLASSEXW windowClass {};
        windowClass.cbSize = sizeof (windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = Impl::proc;
        windowClass.hInstance = win32::thisModule();
        windowClass.hCursor = LoadCursorW (nullptr, IDC_ARROW);
        windowClass.hbrBackground = reinterpret_cast<HBRUSH> (COLOR_WINDOW + 1);
        // The program's own icon, when its resources have one (resource 1, as the .rc files give it).
        windowClass.hIcon = LoadIconW (GetModuleHandleW (nullptr), MAKEINTRESOURCEW (1));
        windowClass.lpszClassName = className;
        return RegisterClassExW (&windowClass) != 0;
    }();
    (void) registered;

    CreateWindowExW (0, className, L"", resizableStyle, CW_USEDEFAULT, CW_USEDEFAULT, 400, 300,
                     nullptr, nullptr, win32::thisModule(), impl.get());
    if (impl->window != nullptr)
        setBounds (bounds);
}

AppWindow::~AppWindow()
{
    if (impl->window == nullptr)
        return;
    SetWindowLongPtrW (impl->window, GWLP_USERDATA, 0);
    if (impl->content != nullptr && IsWindow (impl->content) && GetParent (impl->content) == impl->window)
    {
        // The content belongs to whoever made it: it leaves before the window goes.
        ShowWindow (impl->content, SW_HIDE);
        SetParent (impl->content, nullptr);
        SetWindowLongPtrW (impl->content, GWL_STYLE, (GetWindowLongPtrW (impl->content, GWL_STYLE) & ~WS_CHILD) | WS_POPUP);
    }
    DestroyWindow (impl->window);
}

AppWindow::AppWindow (Bounds bounds, ForAnotherWindow) : AppWindow (bounds)
{
    // No frame: the program it goes into draws one.
    SetWindowLongPtrW (impl->window, GWL_STYLE, static_cast<LONG_PTR> (WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS));
    SetWindowPos (impl->window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

bool AppWindow::embedIn (std::int64_t parent, int width, int height)
{
    auto* other = reinterpret_cast<HWND> (static_cast<std::intptr_t> (parent));
    if (impl->window == nullptr || ! IsWindow (other))
        return false;
    SetWindowLongPtrW (impl->window, GWL_STYLE, static_cast<LONG_PTR> (WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS));
    if (SetParent (impl->window, other) == nullptr && GetAncestor (impl->window, GA_PARENT) != other)
    {
        leaveParent();
        return false;
    }
    SetWindowPos (impl->window, HWND_TOP, 0, 0, std::max (1, width), std::max (1, height), SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    return true;
}

void AppWindow::resizeEmbedded (int width, int height)
{
    SetWindowPos (impl->window, nullptr, 0, 0, std::max (1, width), std::max (1, height), SWP_NOZORDER | SWP_NOACTIVATE);
}

void AppWindow::leaveParent()
{
    ShowWindow (impl->window, SW_HIDE);
    SetParent (impl->window, nullptr);
    SetWindowLongPtrW (impl->window, GWL_STYLE, static_cast<LONG_PTR> (WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS));
}

void AppWindow::setTitle (const std::string& title)
{
    SetWindowTextW (impl->window, win32::wide (title).c_str());
}

void AppWindow::setBounds (Bounds bounds)
{
    const auto s = impl->scale();
    const auto outer = impl->outerSize (win32::toPixels (std::max (1, bounds.width), s), win32::toPixels (std::max (1, bounds.height), s));
    SetWindowPos (impl->window, nullptr, win32::toPixels (bounds.x, s), win32::toPixels (bounds.y, s), outer.cx, outer.cy,
                  SWP_NOZORDER | SWP_NOACTIVATE);
}

Bounds AppWindow::getBounds() const
{
    // A minimised or maximised window reports where it goes back to.
    WINDOWPLACEMENT placement {};
    placement.length = sizeof (placement);
    RECT frame {};
    if (! IsIconic (impl->window) || ! GetWindowPlacement (impl->window, &placement))
        GetWindowRect (impl->window, &frame);
    else
        frame = placement.rcNormalPosition;
    const auto s = impl->scale();
    const auto empty = impl->outerSize (0, 0);
    return { win32::toLogical (frame.left, s), win32::toLogical (frame.top, s),
             win32::toLogical (frame.right - frame.left - empty.cx, s), win32::toLogical (frame.bottom - frame.top - empty.cy, s) };
}

void AppWindow::setContentSize (int width, int height)
{
    const auto s = impl->scale();
    const auto outer = impl->outerSize (win32::toPixels (std::max (1, width), s), win32::toPixels (std::max (1, height), s));
    SetWindowPos (impl->window, nullptr, 0, 0, outer.cx, outer.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void AppWindow::setMinimumSize (int width, int height)
{
    impl->minWidth = width;
    impl->minHeight = height;
}

void AppWindow::setResizable (bool resizable)
{
    auto style = GetWindowLongPtrW (impl->window, GWL_STYLE);
    style = (style & ~static_cast<LONG_PTR> (resizableStyle)) | static_cast<LONG_PTR> (resizable ? resizableStyle : fixedStyle);
    SetWindowLongPtrW (impl->window, GWL_STYLE, style);
    SetWindowPos (impl->window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void AppWindow::setVisible (bool visible)
{
    ShowWindow (impl->window, visible ? SW_SHOWNORMAL : SW_HIDE);
    if (visible)
        UpdateWindow (impl->window);
}

bool AppWindow::isVisible() const { return IsWindowVisible (impl->window) != FALSE; }

Bounds AppWindow::workArea() const
{
    MONITORINFO monitor {};
    monitor.cbSize = sizeof (monitor);
    if (! GetMonitorInfoW (MonitorFromWindow (impl->window, MONITOR_DEFAULTTONEAREST), &monitor))
        return {};
    const auto s = impl->scale();
    const auto& area = monitor.rcWork;
    return { win32::toLogical (area.left, s), win32::toLogical (area.top, s),
             win32::toLogical (area.right - area.left, s), win32::toLogical (area.bottom - area.top, s) };
}

AppWindow::FrameSize AppWindow::frameSize() const
{
    const auto s = impl->scale();
    const auto empty = impl->outerSize (0, 0);
    return { win32::toLogical (empty.cx, s), win32::toLogical (empty.cy, s) };
}

void AppWindow::centre()
{
    MONITORINFO monitor {};
    monitor.cbSize = sizeof (monitor);
    if (! GetMonitorInfoW (MonitorFromWindow (impl->window, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    RECT frame {};
    GetWindowRect (impl->window, &frame);
    const int width = frame.right - frame.left, height = frame.bottom - frame.top;
    const auto& area = monitor.rcWork;
    SetWindowPos (impl->window, nullptr, area.left + (area.right - area.left - width) / 2,
                  area.top + (area.bottom - area.top - height) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void AppWindow::toFront()
{
    if (IsIconic (impl->window))
        ShowWindow (impl->window, SW_RESTORE);
    SetForegroundWindow (impl->window);
    BringWindowToTop (impl->window);
}

void AppWindow::setContent (WebView& view) { setContent (view.nativeHandle()); }

void AppWindow::setContent (void* nativeView)
{
    auto* child = static_cast<HWND> (nativeView);
    impl->content = child;
    if (child == nullptr)
        return;
    auto style = GetWindowLongPtrW (child, GWL_STYLE);
    SetWindowLongPtrW (child, GWL_STYLE, (style & ~static_cast<LONG_PTR> (WS_POPUP | WS_CAPTION | WS_THICKFRAME)) | WS_CHILD | WS_VISIBLE);
    SetParent (child, impl->window);
    RECT inside {};
    GetClientRect (impl->window, &inside);
    MoveWindow (child, 0, 0, inside.right, inside.bottom, TRUE);
    ShowWindow (child, SW_SHOW);
}

void* AppWindow::nativeHandle() const { return impl->window; }

std::int64_t AppWindow::embeddingHandle() const
{
    return static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> (impl->window));
}

} // namespace cw
