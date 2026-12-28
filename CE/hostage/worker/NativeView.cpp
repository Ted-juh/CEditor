// NativeView.cpp — NativeView.h on X11 and Win32. macOS: NativeViewMac.mm.

#include "NativeView.h"
#include "MessageLoop.h"

#include <algorithm>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined (__linux__)
 #include <X11/Xlib.h>
#endif

namespace conspire::host::worker::nativeView
{

#if defined (__linux__)
namespace
{
int ignoreErrors (Display*, XErrorEvent*) { return 0; }

/** Runs `work` with X errors ignored: the view is another program's window on our connection,
    and may be gone. */
template <typename Work>
void quietly (Display* display, Work&& work)
{
    XSync (display, False);
    auto* previous = XSetErrorHandler (&ignoreErrors);
    work();
    XSync (display, False);
    XSetErrorHandler (previous);
}
}

bool size (std::uintptr_t view, int& width, int& height)
{
    auto* display = MessageLoop::instance().display();
    if (display == nullptr || view == 0) return false;
    XWindowAttributes attributes {};
    bool read = false;
    quietly (display, [&] { read = XGetWindowAttributes (display, static_cast<Window> (view), &attributes) != 0; });
    if (! read) return false;
    width = attributes.width;
    height = attributes.height;
    return true;
}

void embed (std::uintptr_t view, std::uintptr_t parent)
{
    auto* display = MessageLoop::instance().display();
    if (display == nullptr || view == 0 || parent == 0 || view == parent) return;
    quietly (display, [&]
    {
        Window root = 0, current = 0;
        Window* children = nullptr;
        unsigned count = 0;
        if (XQueryTree (display, static_cast<Window> (view), &root, &current, &children, &count) == 0) return;
        if (children != nullptr) XFree (children);
        if (current == static_cast<Window> (parent)) return;
        XReparentWindow (display, static_cast<Window> (view), static_cast<Window> (parent), 0, 0);
        XMapWindow (display, static_cast<Window> (view));
    });
}

void resize (std::uintptr_t view, int width, int height)
{
    auto* display = MessageLoop::instance().display();
    if (display == nullptr || view == 0) return;
    quietly (display, [&]
    {
        XResizeWindow (display, static_cast<Window> (view), static_cast<unsigned> (std::max (1, width)),
                       static_cast<unsigned> (std::max (1, height)));
    });
}

#elif defined (_WIN32)

bool size (std::uintptr_t view, int& width, int& height)
{
    RECT area {};
    if (view == 0 || ! GetClientRect (reinterpret_cast<HWND> (view), &area)) return false;
    width = area.right - area.left;
    height = area.bottom - area.top;
    return true;
}

void embed (std::uintptr_t view, std::uintptr_t parent)
{
    const auto child = reinterpret_cast<HWND> (view), frame = reinterpret_cast<HWND> (parent);
    if (child == nullptr || frame == nullptr || child == frame || ! IsWindow (child)) return;
    if (GetParent (child) == frame) return;
    const auto style = GetWindowLongPtrW (child, GWL_STYLE);
    SetWindowLongPtrW (child, GWL_STYLE, (style & ~(LONG_PTR) (WS_POPUP | WS_CAPTION | WS_THICKFRAME)) | WS_CHILD);
    SetParent (child, frame);
    SetWindowPos (child, nullptr, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    ShowWindow (child, SW_SHOWNA);
}

void resize (std::uintptr_t view, int width, int height)
{
    if (view != 0)
        SetWindowPos (reinterpret_cast<HWND> (view), nullptr, 0, 0, std::max (1, width), std::max (1, height),
                      SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

#elif ! defined (__APPLE__)

bool size (std::uintptr_t, int&, int&) { return false; }
void embed (std::uintptr_t, std::uintptr_t) {}
void resize (std::uintptr_t, int, int) {}

#endif

} // namespace conspire::host::worker::nativeView
