#include "EditorFrame.h"
#include "MessageLoop.h"

#include <algorithm>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined (__linux__)
 #include <X11/Xlib.h>
 #include <X11/Xutil.h>
#endif

namespace conspire::host::worker
{

#if defined (__linux__)
namespace
{
int lastXError = 0;
int (*previousHandler) (Display*, XErrorEvent*) = nullptr;
int recordXError (Display*, XErrorEvent* event) { lastXError = event->error_code; return 0; }
int ignoreXError (Display*, XErrorEvent*) { return 0; }

/** Runs `work` with X errors recorded rather than fatal; true when none came. */
template <typename Work>
bool withoutXErrors (Display* display, Work&& work)
{
    XSync (display, False);
    lastXError = 0;
    previousHandler = XSetErrorHandler (&recordXError);
    work();
    XSync (display, False);
    XSetErrorHandler (previousHandler);
    return lastXError == 0;
}

/** A window of its own: its smallest and largest size are `width` x `height` when it is a fixed
    size, which a window manager takes as no border to drag; any size from 1 x 1 when not. */
void setSizeHints (Display* display, Window window, bool fixed, int width, int height)
{
    XSizeHints hints {};
    hints.flags = PMinSize;
    hints.min_width = hints.min_height = 1;
    if (fixed)
    {
        hints.flags |= PMaxSize;
        hints.min_width = hints.max_width = std::max (1, width);
        hints.min_height = hints.max_height = std::max (1, height);
    }
    XSetWMNormalHints (display, window, &hints);
}

bool windowExists (Display* display, Window window)
{
    XWindowAttributes attributes {};
    bool exists = false;
    withoutXErrors (display, [&] { exists = XGetWindowAttributes (display, window, &attributes) != 0; });
    return exists && lastXError == 0;
}
}

void keepWindowSystemErrorsQuiet() { XSetErrorHandler (&ignoreXError); }

bool EditorFrame::create (std::uintptr_t parent, int width, int height, const std::string& title)
{
    destroy();
    auto* display = MessageLoop::instance().display();
    if (display == nullptr)
        return false;
    auto parentWindow = static_cast<Window> (parent);
    if (parentWindow == 0 || ! windowExists (display, parentWindow))
        parentWindow = DefaultRootWindow (display);
    const auto black = BlackPixel (display, DefaultScreen (display));
    Window made = 0;
    withoutXErrors (display, [&]
    {
        made = XCreateSimpleWindow (display, parentWindow, 0, 0, static_cast<unsigned> (std::max (1, width)),
                                    static_cast<unsigned> (std::max (1, height)), 0, black, black);
    });
    if (made == 0)
        return false;
    window = made;
    knownWidth = std::max (1, width);
    knownHeight = std::max (1, height);
    ownSizes.clear();
    resizable = false;
    topLevel = parentWindow == DefaultRootWindow (display);
    XSelectInput (display, made, StructureNotifyMask | ExposureMask);
    if (topLevel)
    {
        XStoreName (display, made, title.c_str());
        auto deleteAtom = XInternAtom (display, "WM_DELETE_WINDOW", False);
        XSetWMProtocols (display, made, &deleteAtom, 1);
    }
    MessageLoop::instance().watchWindow (made, [this] (const XEvent& event)
    {
        if (event.type == ConfigureNotify && event.xconfigure.window == static_cast<Window> (window))
            sizeChanged (event.xconfigure.width, event.xconfigure.height);
    });
    XMapWindow (display, made);
    XSync (display, False);
    return true;
}

void EditorFrame::destroy()
{
    if (window == 0) return;
    if (auto* display = MessageLoop::instance().display())
    {
        MessageLoop::instance().unwatchWindow (window);
        withoutXErrors (display, [&] { XDestroyWindow (display, static_cast<Window> (window)); });
    }
    window = 0;
}

bool EditorFrame::isValid() const
{
    auto* display = MessageLoop::instance().display();
    return window != 0 && display != nullptr && windowExists (display, static_cast<Window> (window));
}

bool EditorFrame::setParent (std::uintptr_t parent)
{
    auto* display = MessageLoop::instance().display();
    if (window == 0 || display == nullptr) return false;
    auto target = static_cast<Window> (parent);
    if (target == 0 || ! windowExists (display, target)) target = DefaultRootWindow (display);
    return withoutXErrors (display, [&] { XReparentWindow (display, static_cast<Window> (window), target, 0, 0); });
}

void EditorFrame::setSize (int width, int height)
{
    auto* display = MessageLoop::instance().display();
    if (window == 0 || display == nullptr) return;
    width = std::max (1, width);
    height = std::max (1, height);
    // X sends a ConfigureNotify only for a size that changes. The size the window will have once
    // our requests on the way are done (the last of them, or the one it has) asked again would
    // change nothing, and its entry would wait for an event that never comes, then swallow the
    // next drag to that size: it is not asked.
    const auto expected = ownSizes.empty() ? std::pair<int, int> { knownWidth, knownHeight } : ownSizes.back();
    if (expected == std::pair<int, int> { width, height }) return;
    // Its ConfigureNotify comes back later, after any other size asked in between; this one is
    // ours, and is told apart from a size the user or HoSTage gave the window by being on this list.
    if (ownSizes.size() >= 32) ownSizes.erase (ownSizes.begin());
    ownSizes.emplace_back (width, height);
    withoutXErrors (display, [&]
    {
        // A fixed size moves with the plug-in's own request; the window manager holds it there.
        if (topLevel && ! resizable)
            setSizeHints (display, static_cast<Window> (window), true, width, height);
        XResizeWindow (display, static_cast<Window> (window), static_cast<unsigned> (width), static_cast<unsigned> (height));
    });
}

void EditorFrame::setResizable (bool canResize)
{
    resizable = canResize;
    auto* display = MessageLoop::instance().display();
    if (window == 0 || display == nullptr || ! topLevel) return;
    withoutXErrors (display, [&] { setSizeHints (display, static_cast<Window> (window), ! canResize, knownWidth, knownHeight); });
}

void EditorFrame::setVisible (bool visible)
{
    auto* display = MessageLoop::instance().display();
    if (window == 0 || display == nullptr) return;
    withoutXErrors (display, [&]
    {
        if (visible)
        {
            XMapWindow (display, window);
            // GtkPlug sets XEMBED_MAPPED and waits for its embedder to map the child.
            const auto info = XInternAtom (display, "_XEMBED_INFO", True);
            Window root {}, parent {};
            Window* children = nullptr;
            unsigned count = 0;
            if (info == None || ! XQueryTree (display, window, &root, &parent, &children, &count)) return;
            for (unsigned i = 0; i < count; ++i)
            {
                Atom type {};
                int format = 0;
                unsigned long items = 0, remaining = 0;
                unsigned char* data = nullptr;
                if (XGetWindowProperty (display, children[i], info, 0, 2, False, info,
                                        &type, &format, &items, &remaining, &data) == Success
                    && type == info && format == 32 && items == 2 && data != nullptr
                    && (reinterpret_cast<const unsigned long*> (data)[1] & 1UL) != 0)
                    XMapWindow (display, children[i]);
                if (data != nullptr) XFree (data);
            }
            if (children != nullptr) XFree (children);
        }
        else XUnmapWindow (display, static_cast<Window> (window));
    });
}

void EditorFrame::moveOffscreen() {}

void EditorFrame::sendInput (const EditorInputEvent& input)
{
    auto* display = MessageLoop::instance().display();
    if (window == 0 || display == nullptr) return;
    withoutXErrors (display, [&]
    {
        // The deepest window under the point: the plug-in's own, inside its view.
        Window target = static_cast<Window> (window), child = 0;
        int x = static_cast<int> (input.x), y = static_cast<int> (input.y);
        for (int depth = 0; depth < 16; ++depth)
        {
            int cx = 0, cy = 0;
            if (! XTranslateCoordinates (display, target, target, x, y, &cx, &cy, &child) || child == 0)
                break;
            int lx = 0, ly = 0;
            Window ignored = 0;
            XTranslateCoordinates (display, target, child, x, y, &lx, &ly, &ignored);
            target = child;
            x = lx;
            y = ly;
        }
        int rootX = 0, rootY = 0;
        Window ignored = 0;
        XTranslateCoordinates (display, target, DefaultRootWindow (display), x, y, &rootX, &rootY, &ignored);

        XEvent event {};
        const auto button = input.right ? Button3 : Button1;
        const auto buttonMask = input.right ? Button3Mask : Button1Mask;
        if (input.kind == "keyDown" || input.kind == "keyUp")
        {
            auto& key = event.xkey;
            key.type = input.kind == "keyDown" ? KeyPress : KeyRelease;
            key.display = display;
            key.window = target;
            key.root = DefaultRootWindow (display);
            key.time = CurrentTime;
            key.x = x; key.y = y; key.x_root = rootX; key.y_root = rootY;
            key.same_screen = True;
            KeySym symbol = NoSymbol;
            if (input.text.size() == 1) symbol = static_cast<KeySym> (static_cast<unsigned char> (input.text[0]));
            else if (! input.text.empty()) symbol = XStringToKeysym (input.text.c_str());
            key.keycode = symbol != NoSymbol ? XKeysymToKeycode (display, symbol) : static_cast<unsigned> (input.keyCode);
            XSendEvent (display, target, True, input.kind == "keyDown" ? KeyPressMask : KeyReleaseMask, &event);
        }
        else if (input.kind == "wheel")
        {
            const auto steps = static_cast<int> (std::clamp (std::abs (input.dy) / 40.0 + 0.5, 1.0, 10.0));
            for (int i = 0; i < steps; ++i)
                for (const auto type : { ButtonPress, ButtonRelease })
                {
                    auto& b = event.xbutton;
                    b = {};
                    b.type = type;
                    b.display = display;
                    b.window = target;
                    b.root = DefaultRootWindow (display);
                    b.time = CurrentTime;
                    b.x = x; b.y = y; b.x_root = rootX; b.y_root = rootY;
                    b.button = input.dy > 0 ? Button5 : Button4;
                    b.same_screen = True;
                    XSendEvent (display, target, True, type == ButtonPress ? ButtonPressMask : ButtonReleaseMask, &event);
                }
        }
        else if (input.kind == "down" || input.kind == "up")
        {
            auto& b = event.xbutton;
            b.type = input.kind == "down" ? ButtonPress : ButtonRelease;
            b.display = display;
            b.window = target;
            b.root = DefaultRootWindow (display);
            b.time = CurrentTime;
            b.x = x; b.y = y; b.x_root = rootX; b.y_root = rootY;
            b.button = static_cast<unsigned> (button);
            b.state = input.kind == "up" ? static_cast<unsigned> (buttonMask) : 0;
            b.same_screen = True;
            XSendEvent (display, target, True, input.kind == "down" ? ButtonPressMask : ButtonReleaseMask, &event);
        }
        else
        {
            auto& m = event.xmotion;
            m.type = MotionNotify;
            m.display = display;
            m.window = target;
            m.root = DefaultRootWindow (display);
            m.time = CurrentTime;
            m.x = x; m.y = y; m.x_root = rootX; m.y_root = rootY;
            m.state = input.kind == "drag" ? static_cast<unsigned> (buttonMask) : 0;
            m.same_screen = True;
            XSendEvent (display, target, True, PointerMotionMask | ButtonMotionMask, &event);
        }
        XFlush (display);
    });
}

#elif defined (_WIN32)

void keepWindowSystemErrorsQuiet() {}

namespace
{
LRESULT CALLBACK frameProc (HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_SIZE)
        if (auto* frame = reinterpret_cast<EditorFrame*> (GetWindowLongPtrW (window, GWLP_USERDATA)))
            frame->sizeChanged (LOWORD (l), HIWORD (l));
    if (message == WM_ERASEBKGND)
    {
        RECT area;
        GetClientRect (window, &area);
        FillRect (reinterpret_cast<HDC> (w), &area, static_cast<HBRUSH> (GetStockObject (BLACK_BRUSH)));
        return 1;
    }
    return DefWindowProcW (window, message, w, l);
}

const wchar_t* frameClass()
{
    static const wchar_t* name = []
    {
        WNDCLASSW type {};
        type.lpfnWndProc = frameProc;
        type.hInstance = GetModuleHandleW (nullptr);
        type.lpszClassName = L"HoSTageWorkerEditorFrame";
        type.hCursor = LoadCursor (nullptr, IDC_ARROW);
        RegisterClassW (&type);
        return L"HoSTageWorkerEditorFrame";
    }();
    return name;
}

/** The window's whole size for an inside of `width` x `height`: a window of its own has a
    caption and a border around it, a child none. */
SIZE outerSize (HWND window, int width, int height)
{
    RECT r { 0, 0, std::max (1, width), std::max (1, height) };
    const auto style = static_cast<DWORD> (GetWindowLongPtrW (window, GWL_STYLE));
    if ((style & WS_CHILD) == 0)
        AdjustWindowRectEx (&r, style, FALSE, static_cast<DWORD> (GetWindowLongPtrW (window, GWL_EXSTYLE)));
    return { r.right - r.left, r.bottom - r.top };
}
}

bool EditorFrame::create (std::uintptr_t parent, int width, int height, const std::string&)
{
    destroy();
    auto parentWindow = reinterpret_cast<HWND> (parent);
    if (parentWindow != HWND_MESSAGE && (parentWindow == nullptr || ! IsWindow (parentWindow)))
        parentWindow = nullptr;
    const DWORD style = parentWindow != nullptr ? (WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS)
                                                : (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN);
    RECT outside { 0, 0, std::max (1, width), std::max (1, height) };
    if (parentWindow == nullptr)
        AdjustWindowRectEx (&outside, style, FALSE, 0);
    auto made = CreateWindowExW (0, frameClass(), L"", style, 0, 0, outside.right - outside.left, outside.bottom - outside.top,
                                 parentWindow, nullptr, GetModuleHandleW (nullptr), nullptr);
    if (made == nullptr)
        return false;
    window = reinterpret_cast<std::uintptr_t> (made);
    knownWidth = std::max (1, width);
    knownHeight = std::max (1, height);
    resizable = false;
    SetWindowLongPtrW (made, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (this));
    ShowWindow (made, SW_SHOWNA);
    return true;
}

void EditorFrame::destroy()
{
    if (window != 0 && IsWindow (reinterpret_cast<HWND> (window)))
    {
        SetWindowLongPtrW (reinterpret_cast<HWND> (window), GWLP_USERDATA, 0);
        DestroyWindow (reinterpret_cast<HWND> (window));
    }
    window = 0;
}

bool EditorFrame::isValid() const { return window != 0 && IsWindow (reinterpret_cast<HWND> (window)) != FALSE; }

bool EditorFrame::setParent (std::uintptr_t parent)
{
    if (! isValid()) return false;
    const auto target = parent != 0 ? reinterpret_cast<HWND> (parent) : HWND_MESSAGE;
    SetLastError (ERROR_SUCCESS);
    const auto previous = SetParent (reinterpret_cast<HWND> (window), target);
    return previous != nullptr || GetLastError() == ERROR_SUCCESS;
}

void EditorFrame::setSize (int width, int height)
{
    if (! isValid()) return;
    const auto outside = outerSize (reinterpret_cast<HWND> (window), width, height);
    settingSize = true;   // its WM_SIZE comes inside this call, and is ours
    SetWindowPos (reinterpret_cast<HWND> (window), nullptr, 0, 0, outside.cx, outside.cy,
                  SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    settingSize = false;
}

void EditorFrame::setResizable (bool canResize)
{
    resizable = canResize;
    if (! isValid()) return;
    const auto frame = reinterpret_cast<HWND> (window);
    const auto style = GetWindowLongPtrW (frame, GWL_STYLE);
    if ((style & WS_CHILD) != 0) return;   // HoSTage's window around it is sized, not this one
    const auto edges = static_cast<LONG_PTR> (WS_THICKFRAME | WS_MAXIMIZEBOX);
    const auto wanted = canResize ? (style | edges) : (style & ~edges);
    if (wanted == style) return;
    // A border to drag, or none; the inside keeps its size.
    const int width = knownWidth, height = knownHeight;
    settingSize = true;
    SetWindowLongPtrW (frame, GWL_STYLE, wanted);
    const auto outside = outerSize (frame, width, height);
    SetWindowPos (frame, nullptr, 0, 0, outside.cx, outside.cy,
                  SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    settingSize = false;
}

void EditorFrame::setVisible (bool visible)
{
    if (isValid()) ShowWindow (reinterpret_cast<HWND> (window), visible ? SW_SHOWNA : SW_HIDE);
}

void EditorFrame::moveOffscreen()
{
    if (isValid())
        SetWindowPos (reinterpret_cast<HWND> (window), nullptr, -32000, -32000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void EditorFrame::sendInput (const EditorInputEvent& input)
{
    if (! isValid()) return;
    auto target = reinterpret_cast<HWND> (window);
    POINT point { static_cast<LONG> (input.x), static_cast<LONG> (input.y) };
    for (int depth = 0; depth < 16; ++depth)
    {
        auto child = ChildWindowFromPointEx (target, point, CWP_SKIPINVISIBLE | CWP_SKIPTRANSPARENT);
        if (child == nullptr || child == target) break;
        MapWindowPoints (target, child, &point, 1);
        target = child;
    }
    const auto where = MAKELPARAM (point.x, point.y);
    if (input.kind == "down")
        PostMessageW (target, input.right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, input.right ? MK_RBUTTON : MK_LBUTTON, where);
    else if (input.kind == "up")
        PostMessageW (target, input.right ? WM_RBUTTONUP : WM_LBUTTONUP, 0, where);
    else if (input.kind == "drag")
        PostMessageW (target, WM_MOUSEMOVE, input.right ? MK_RBUTTON : MK_LBUTTON, where);
    else if (input.kind == "move")
        PostMessageW (target, WM_MOUSEMOVE, 0, where);
    else if (input.kind == "wheel")
    {
        POINT screen = point;
        ClientToScreen (target, &screen);
        PostMessageW (target, WM_MOUSEWHEEL, MAKEWPARAM (0, static_cast<short> (-input.dy * 3)), MAKELPARAM (screen.x, screen.y));
    }
    else if (input.kind == "keyDown" || input.kind == "keyUp")
    {
        PostMessageW (target, input.kind == "keyDown" ? WM_KEYDOWN : WM_KEYUP, static_cast<WPARAM> (input.keyCode), 0);
        if (input.kind == "keyDown" && input.text.size() == 1)
            PostMessageW (target, WM_CHAR, static_cast<WPARAM> (static_cast<unsigned char> (input.text[0])), 0);
    }
}

#elif defined (__APPLE__)

// macOS: EditorFrameMac.mm, a Cocoa window of the worker's own.

#else

// Any other system: no frame.
void keepWindowSystemErrorsQuiet() {}
bool EditorFrame::create (std::uintptr_t, int, int, const std::string&) { return false; }
void EditorFrame::destroy() { window = 0; }
bool EditorFrame::isValid() const { return false; }
bool EditorFrame::setParent (std::uintptr_t) { return false; }
void EditorFrame::setSize (int, int) {}
void EditorFrame::setResizable (bool canResize) { resizable = canResize; }
void EditorFrame::setVisible (bool) {}
void EditorFrame::moveOffscreen() {}
void EditorFrame::sendInput (const EditorInputEvent&) {}

#endif

void EditorFrame::sizeChanged (int width, int height)
{
    const auto own = std::find (ownSizes.begin(), ownSizes.end(), std::pair<int, int> { width, height });
    const bool ours = settingSize || own != ownSizes.end();
    if (own != ownSizes.end()) ownSizes.erase (ownSizes.begin(), own + 1);
    const bool same = width == knownWidth && height == knownHeight;
    knownWidth = width;
    knownHeight = height;
    if (! ours && ! same && width > 0 && height > 0 && onResized != nullptr)
        onResized (width, height);
}

} // namespace conspire::host::worker
